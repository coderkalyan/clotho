// 6.21, 8.9, 10.6.2: only non-static class properties are barred from being forced. A
// static property can be, and the force overrides writes from a static method.
class C;
  static logic [7:0] s = 8'd0;

  static function void set(input logic [7:0] x);
    s = x;
  endfunction
endclass

module top;
  C h;

  initial begin
    h = new;
    force h.s = 8'd170;
    #1 C::set(8'd3);
    #1 $display("written while forced: %0d", h.s);
    release h.s;
    C::set(8'd5);
    #1 $display("released and written: %0d", h.s);
  end
endmodule
