`timescale 1ns/1ps

// A Moore detector for the bit sequence 1011 (overlapping) and a Mealy one for 110,
// both clocked by the same stream. The stimulus changes on the falling edge, so the
// rising-edge logic never races it.
module moore_1011 (
  input  logic clk, rst, din,
  output logic hit
);
  typedef enum logic [2:0] {S0, S1, S10, S101, S1011} state_t;
  state_t state, next;
  always_ff @(posedge clk)
    if (rst) state <= S0;
    else     state <= next;
  always_comb begin
    next = state;
    case (state)
      S0:    if (din) next = S1;    else next = S0;
      S1:    if (din) next = S1;    else next = S10;
      S10:   if (din) next = S101;  else next = S0;
      S101:  if (din) next = S1011; else next = S10;
      S1011: if (din) next = S1;    else next = S10;
      default: next = S0;
    endcase
  end
  assign hit = state == S1011;
endmodule

module mealy_110 (
  input  logic clk, rst, din,
  output logic hit
);
  localparam [1:0] A = 2'd0, B = 2'd1, C = 2'd2;
  logic [1:0] state;
  always @(posedge clk)
    if (rst) state <= A;
    else case (state)
      A: state <= din ? B : A;
      B: state <= din ? C : A;
      C: state <= din ? C : A;
      default: state <= 2'bxx;
    endcase
  assign hit = state == C && !din;
endmodule

module tb;
  logic clk, rst, din;
  logic moore_hit, mealy_hit;
  moore_1011 m1 (.clk, .rst, .din, .hit(moore_hit));
  mealy_110  m2 (.clk, .rst, .din, .hit(mealy_hit));

  // The loop variable is the module's: a for loop's own declaration lives in an implicit
  // block whose dump scope name each tool picks (Clotho unnamedblk1, Icarus $ivl_for_loop0).
  int i;
  localparam logic [31:0] STREAM = 32'b1011_0110_1101_1101_0110_1100_1011_0111;

  initial begin
    clk <= 0;
    rst <= 1;
    din <= 0;
  end
  always #5 clk = ~clk;

  initial begin
    $dumpfile("fsm.vcd");
    $dumpvars;
    @(negedge clk) $display("%0t before reset: moore=%b mealy=%b", $time, moore_hit, mealy_hit);
    @(negedge clk) rst = 0;
    for (i = 31; i >= 0; i--) begin
      din = STREAM[i];
      @(posedge clk) $strobe("%0t din=%b moore=%b mealy=%b state=%0d/%0d", $time, din, moore_hit,
                             mealy_hit, m1.state, m2.state);
      @(negedge clk);
    end
    $finish;
  end
endmodule
