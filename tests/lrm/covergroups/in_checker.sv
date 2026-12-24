// A covergroup can be declared in a checker and refer to its formals.
checker chk (logic clk, logic [1:0] v);
  covergroup cg @(posedge clk);
    is1: coverpoint v { bins b = {1}; }
    is2: coverpoint v { bins b = {2}; }
  endgroup
  cg c = new();
  final $display("1=%0.0f 2=%0.0f", c.is1.get_inst_coverage(), c.is2.get_inst_coverage());
endchecker
module top;
  logic clk = 0;
  logic [1:0] x = 0;
  chk k(clk, x);
  initial begin
    #1 x = 1;
    #1 clk = 1;
    #1 x = 2;
    #1 $finish;
  end
endmodule
