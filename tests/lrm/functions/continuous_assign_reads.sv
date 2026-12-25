// 10.3, 10.3.2, 11.5: a continuous assignment reacts to a variable that is read only
// inside the function it calls, or inside a function called by that one. This is a
// ruling: the LRM does not say so of functions expressly.
module top;
  int arg = 1;
  int other = 2;
  int v;
  wire [31:0] w;
  int n;

  function automatic int direct(int a);
    return a * 10 + other;
  endfunction

  function automatic int nested(int a);
    return direct(a) + 1000;
  endfunction

  assign v = direct(arg);
  assign w = direct(arg);
  assign n = nested(arg);

  initial begin
    #1;
    $display("start: variable %0d", v);
    $display("start: net %0d", w);
    $display("start: nested %0d", n);
    other = 3;
    #1;
    $display("other changed: variable %0d", v);
    $display("other changed: net %0d", w);
    $display("other changed: nested %0d", n);
    arg = 4;
    #1;
    $display("argument changed: variable %0d", v);
    $display("argument changed: net %0d", w);
    $display("argument changed: nested %0d", n);
  end
endmodule
