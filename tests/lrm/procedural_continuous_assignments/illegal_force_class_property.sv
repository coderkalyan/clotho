class C;
  int x;
endclass
module top;
  C h;
  initial begin
    h = new;
    force h.x = 1;
  end
endmodule
