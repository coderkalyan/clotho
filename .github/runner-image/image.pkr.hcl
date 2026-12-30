packer {
  required_plugins {
    amazon = {
      source  = "github.com/hashicorp/amazon"
      version = "1.8.4"
    }
  }
}

variable "region" { type = string }
variable "subnet_id" { type = string }
variable "base_ami" { type = string }
variable "root_device" { type = string }
variable "container" { type = string }
variable "work" { type = string }

source "amazon-ebs" "build" {
  region        = var.region
  subnet_id     = var.subnet_id
  source_ami    = var.base_ami
  instance_type = "c8i.xlarge"
  ami_name      = "clotho-build-x64-${formatdate("YYYYMMDDhhmmss", timestamp())}"

  # The base image's own disk is 4 GB. The machine grows its file system when it starts.
  launch_block_device_mappings {
    device_name           = var.root_device
    volume_type           = "gp3"
    volume_size           = 20
    throughput            = 500
    iops                  = 4000
    delete_on_termination = true
  }

  ssh_username                              = "ubuntu"
  associate_public_ip_address               = true
  temporary_security_group_source_public_ip = true
  # The base image has SSH turned off.
  user_data = <<-SCRIPT
    #!/bin/bash
    set -e
    systemctl unmask ssh.service
    systemctl start ssh.service
  SCRIPT

  run_tags = { Name = "clotho-build-x64 (Packer)" }
  tags     = { Name = "clotho-build-x64" }
}

build {
  sources = ["source.amazon-ebs.build"]

  provisioner "file" {
    source      = "${var.work}/checkout"
    destination = "/home/ubuntu"
  }

  provisioner "shell" {
    execute_command = "sudo -n bash '{{ .Path }}' ${var.container}"
    script          = "${path.root}/provision.sh"
  }

  # From runs-on: clears the state of this machine and turns SSH off again.
  provisioner "shell" {
    execute_command = "sudo -n bash '{{ .Path }}'"
    script          = "${var.work}/finalize.sh"
  }
}
