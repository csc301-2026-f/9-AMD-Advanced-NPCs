# Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
"""SB3 backend for the Schola benchmarks: stock Schola gRPC env + Stable-Baselines3, matched hyperparameters.

Connects to an Unreal instance already running the map with -ScholaPort=<port> -ScholaDisableScript,
trains for --steps env steps, and writes the same per-episode CSV as URLToolsGymConnector.
"""
import argparse
import csv
import time

from stable_baselines3 import PPO, SAC
from stable_baselines3.common.callbacks import BaseCallback

from schola.core.protocols.protobuf.grpc_protocol import GrpcProtocol
from schola.core.simulators.external_simulator import ExternalSimulator
from schola.sb3.env import VecEnv

# Matched to Config/ScholaRLTools.json profiles (SB3 defaults). Network: 64x64 tanh (PPO), 64x64 relu (SAC; see Q28, BLAS pending).
PPO_KWARGS = dict(n_steps=2048, batch_size=64, n_epochs=10, learning_rate=3e-4, gamma=0.99, gae_lambda=0.95,
                  clip_range=0.2, ent_coef=0.0, normalize_advantage=True)
SAC_KWARGS = dict(batch_size=256, buffer_size=100_000, learning_starts=256, learning_rate=3e-4, gamma=0.99,
                  tau=0.005, train_freq=1, gradient_steps=1, ent_coef="auto",
                  policy_kwargs=dict(net_arch=[64, 64]))


class EpisodeCsv(BaseCallback):
    """Same columns as URLToolsGymConnector so one report script reads both backends."""

    def __init__(self, path):
        super().__init__()
        self.file = open(path, "w", newline="")
        self.writer = csv.writer(self.file)
        self.writer.writerow(["env_steps", "wall_seconds", "gradient_updates", "episode", "env", "agent",
                              "episode_reward", "episode_length", "terminated", "truncated", "waiting_frames"])
        self.episodes = 0
        self.returns = None
        self.lengths = None
        self.start = time.perf_counter()

    def _on_step(self):
        rewards, dones, infos = self.locals["rewards"], self.locals["dones"], self.locals["infos"]
        if self.returns is None:
            self.returns = [0.0] * len(rewards)
            self.lengths = [0] * len(rewards)
        for i, (r, d) in enumerate(zip(rewards, dones)):
            self.returns[i] += float(r)
            self.lengths[i] += 1
            if d:
                self.episodes += 1
                truncated = bool(infos[i].get("TimeLimit.truncated", False))
                self.writer.writerow([self.num_timesteps, f"{time.perf_counter() - self.start:.3f}",
                                      self.model._n_updates, self.episodes, i, "SingleAgent",
                                      f"{self.returns[i]:.6f}", self.lengths[i], int(not truncated), int(truncated), 0])
                self.file.flush()
                self.returns[i], self.lengths[i] = 0.0, 0
        return True

    def _on_training_end(self):
        self.file.close()


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--algorithm", choices=["PPO", "SAC"], required=True)
    p.add_argument("--steps", type=int, required=True)
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--port", type=int, default=8000)
    p.add_argument("--csv", required=True)
    a = p.parse_args()

    env = VecEnv(ExternalSimulator(), GrpcProtocol(url="localhost", port=a.port, environment_start_timeout=600))  # Unreal boot can exceed the 45 s default
    # Dict observations need SB3's multi-input policy; a flat Box (e.g. Maze) uses the plain MLP policy.
    policy = "MultiInputPolicy" if hasattr(env.observation_space, "spaces") else "MlpPolicy"
    print(f"observation space {env.observation_space}, action space {env.action_space}, policy {policy}", flush=True)
    if a.algorithm == "PPO":
        model = PPO(policy, env, seed=a.seed, verbose=0, **PPO_KWARGS)
    else:
        model = SAC(policy, env, seed=a.seed, verbose=0, **SAC_KWARGS)
    start = time.perf_counter()
    model.learn(total_timesteps=a.steps, callback=EpisodeCsv(a.csv))
    seconds = time.perf_counter() - start
    print(f"SB3 {a.algorithm}: {a.steps} steps in {seconds:.1f}s = {a.steps / seconds:.0f} steps/s, "
          f"{model._n_updates} gradient updates")
    env.close()


if __name__ == "__main__":
    main()
