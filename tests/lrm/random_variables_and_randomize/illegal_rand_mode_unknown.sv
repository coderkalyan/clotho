class C;
  rand bit [3:0] x;
endclass

module top;
  C p = new;

  initial begin
    p.missing.rand_mode(0);
  end
endmodule
