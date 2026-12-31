// 11.4.14.1, 8.18: a protected member of the base class is accessible, and so streamable, in a derived class.
module top;
  class Base;
    protected byte a = 8'h12;
  endclass
  class Derived extends Base;
    byte b = 8'h34;
    function logic [15:0] pack();
      logic [15:0] r;
      r = {>>{this}};
      return r;
    endfunction
  endclass
  Derived d;
  initial begin
    d = new;
    $display("%h", d.pack());
  end
endmodule
