// 35.6, 13.5.3, 13.5.4: defaults and binding by name in calls of an import. ldexp(x, e) is
// x * 2**e. A default is evaluated at each call, in the scope of the import.
package p;
  int base = 3;
  import "DPI-C" function real ldexp(input real x = 1.0, input int e = base);
  import "DPI-C" ldexp = function real quarter(input real x, input int e = -2);
endpackage

module t;
  int base = 50;
  initial begin
    $display("all omitted %0.1f", p::ldexp());
    $display("last omitted %0.1f", p::ldexp(3.0));
    $display("first omitted %0.1f", p::ldexp(, 4));
    $display("one by name %0.1f", p::ldexp(.e(2)));
    $display("both by name %0.1f", p::ldexp(.e(1), .x(5.0)));
    $display("position and name %0.1f", p::ldexp(7.0, .e(1)));
    p::base = 1;
    $display("default changed %0.1f", p::ldexp(3.0));
    $display("other import %0.1f", p::quarter(10.0));
  end
endmodule
