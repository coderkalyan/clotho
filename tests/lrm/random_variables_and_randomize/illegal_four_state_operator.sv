class C;
  rand bit [3:0] x;
  constraint k { x === 4'b0101; }
endclass

module top;
  C p = new;
endmodule
