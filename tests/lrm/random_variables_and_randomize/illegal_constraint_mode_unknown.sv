class C;
  rand bit [3:0] x;
  constraint k { x < 4'd9; }
endclass

module top;
  C p = new;

  initial begin
    p.missing.constraint_mode(0);
  end
endmodule
