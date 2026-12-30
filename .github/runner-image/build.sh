#!/usr/bin/env bash
# Builds the machine image for linux-x64 CI in the AWS account that is logged in. Meant for AWS
# CloudShell. It starts one c8i.xlarge for some minutes, saves an image of it and deletes it.
set -euo pipefail

region=${REGION:-us-east-2}
stack=${STACK:-clotho-ci-runs-on}
base=runs-on-v2.2-ubuntu26-minimal-x64
container=quay.io/pypa/manylinux_2_28_x86_64@sha256:277f0f39fe27975b3e40beaab66f459089f574bd0429b84baa319052a9fada8a
packer_version=1.16.3
packer_sha256=9d625866a239583652e6ea210234abfd6416a27459cd482e5a03a845b9726d6c
# Of https://github.com/runs-on/runner-images-for-aws
finalize_commit=26169a81397ecf8477cb8222a99d802d19aaf747
finalize_sha256=85a3303a8eaa7d72fa668f4482998aaddfcffc27437ac593ec8e3c6963bd3025

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
work=$root/.scratch/runner-image
mkdir -p "$work/checkout/.github" "$work/checkout/libcrv"

export AWS_REGION=$region AWS_PAGER=
echo "account $(aws sts get-caller-identity --query Account --output text), region $region"

read -r ami device name < <(aws ec2 describe-images --owners 135269210855 self \
    --filters "Name=name,Values=$base-*" Name=state,Values=available \
    --query 'sort_by(Images,&CreationDate)[-1].[ImageId,RootDeviceName,Name]' --output text)
if [ "${ami:-None}" = None ]; then
    echo "no image named $base-* in $region" >&2
    exit 1
fi
echo "base image $name ($ami)"

subnet=${SUBNET_ID:-$(aws ec2 describe-subnets \
    --filters "Name=tag:aws:cloudformation:stack-name,Values=$stack*" Name=map-public-ip-on-launch,Values=true \
    --query 'Subnets[0].SubnetId' --output text)}
if [ "$subnet" = None ]; then
    echo "found no public subnet of the stack $stack. Choose one and set SUBNET_ID:" >&2
    aws ec2 describe-subnets --output table \
        --query 'Subnets[].[SubnetId,AvailabilityZone,MapPublicIpOnLaunch,Tags[?Key==`Name`]|[0].Value]' >&2
    exit 1
fi
echo "subnet $subnet"

if [ ! -x "$work/packer" ]; then
    curl -fsSL -o "$work/packer.zip" \
        "https://releases.hashicorp.com/packer/$packer_version/packer_${packer_version}_linux_amd64.zip"
    echo "$packer_sha256  $work/packer.zip" | sha256sum -c -
    unzip -oq "$work/packer.zip" packer -d "$work"
fi
curl -fsSL -o "$work/finalize.sh" \
    "https://raw.githubusercontent.com/runs-on/runner-images-for-aws/$finalize_commit/examples/custom-ami/finalize.sh"
echo "$finalize_sha256  $work/finalize.sh" | sha256sum -c -

cp -r "$root/.github/scripts" "$root/.github/runner-image" "$work/checkout/.github/"
cp "$root/libcrv/rust-toolchain.toml" "$work/checkout/libcrv/"

"$work/packer" init "$here"
set -- -var "region=$region" -var "subnet_id=$subnet" -var "base_ami=$ami" -var "root_device=$device" \
    -var "container=$container" -var "work=$work" "$here"
"$work/packer" validate "$@"
if [ -n "${CHECK_ONLY:-}" ]; then exit; fi
"$work/packer" build -timestamp-ui "$@"
