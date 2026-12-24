// At the first tick $past gives the expression evaluated on the default sampled values
// of its variables and nets.
module top;
  bit clk;
  logic [3:0] a = 3;
  bit [3:0] b;
  logic [3:0] u;
  wire [3:0] w = 4'd5;
  bit sum_ok, two_state_ok, four_state_ok, net_ok;

  cover property (@(posedge clk) $past(a + b + 4'd1) === 4'd4) sum_ok = 1;
  cover property (@(posedge clk) $past(b) === 4'b0000) two_state_ok = 1;
  cover property (@(posedge clk) $past(u) === 4'bxxxx) four_state_ok = 1;
  cover property (@(posedge clk) $past(w) === 4'bxxxx) net_ok = 1;

  initial begin
    a = 7;
    b = 7;
    u = 7;
    #5 clk = 1;
    #5;
    $display("sum: holds=%b", sum_ok);
    $display("2-state variable: holds=%b", two_state_ok);
    $display("4-state variable: holds=%b", four_state_ok);
    $display("net: holds=%b", net_ok);
  end
endmodule
