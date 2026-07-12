// Clotho stub: upstream uses SV classes + randomization (unsupported).
// CoreMark needs no interrupts, so all IRQ outputs are tied inactive.
module cv32e40p_random_interrupt_generator (
    input  logic        rst_ni,
    input  logic        clk_i,
    input  logic        irq_i,
    input  logic        irq_ack_i,
    output logic [18:0] irq_rnd_lines_o,
    output logic        irq_ack_o,
    input  logic [31:0] irq_mode_i,
    input  logic [31:0] irq_min_cycles_i,
    input  logic [31:0] irq_max_cycles_i,
    input  logic [31:0] irq_min_id_i,
    input  logic [31:0] irq_max_id_i,
    output logic [31:0] irq_act_id_o,
    output logic        irq_id_we_o,
    input  logic [31:0] irq_pc_id_i,
    input  logic [31:0] irq_pc_trig_i,
    input  logic [31:0] irq_lines_i
);
  assign irq_rnd_lines_o = 19'b0;
  assign irq_ack_o       = 1'b0;
  assign irq_act_id_o    = 32'b0;
  assign irq_id_we_o     = 1'b0;
endmodule
