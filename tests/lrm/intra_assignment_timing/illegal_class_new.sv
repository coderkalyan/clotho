// new is not an expression, and its own form of assignment takes no timing control.
class C;
endclass
module t;
  C h;
  initial h = #5 new;
endmodule
