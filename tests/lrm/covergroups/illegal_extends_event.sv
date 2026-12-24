// covergroup extends takes no coverage event; the base's is used.
module top;
  class B;
    bit clk;
    bit x;
    covergroup cg @(posedge clk);
      p: coverpoint x { bins one = {1}; }
    endgroup
  endclass
  class D extends B;
    covergroup extends cg @(negedge clk);
      q: coverpoint x { bins zero = {0}; }
    endgroup
  endclass
endmodule
