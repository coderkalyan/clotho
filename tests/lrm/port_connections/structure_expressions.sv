// 10.8, 23.3.3.2: an unpacked structure port can be connected to an assignment
// pattern or to a function call, and follows their operands.
typedef struct {
  int a;
  int b;
} pair_t;

function automatic pair_t make(input int a, input int b);
  return '{a, b};
endfunction

module child(input var pair_t p);
endmodule

module top;
  int x, y;
  child pattern('{x, y});
  child call(make(x, y));

  initial begin
    x = 1;
    y = 2;
    #1 $display("pattern %0d %0d", pattern.p.a, pattern.p.b);
    $display("function %0d %0d", call.p.a, call.p.b);
    y = 5;
    #1 $display("pattern %0d %0d", pattern.p.a, pattern.p.b);
    $display("function %0d %0d", call.p.a, call.p.b);
  end
endmodule
