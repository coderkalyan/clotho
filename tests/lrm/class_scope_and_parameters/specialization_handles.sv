// 8.25: a specialization is a type like any other: for queue elements, arguments,
// return values and the type parameter of another specialization.
class Box #(type T = int);
  T v;
  function new(T x);
    v = x;
  endfunction
  function Box#(T) copy();
    Box#(T) b;
    b = new(v);
    return b;
  endfunction
endclass

module t;
  function automatic Box#(byte) make(byte x);
    Box#(byte) b;
    b = new(x);
    return b;
  endfunction
  function automatic int read(Box#(byte) b);
    return b.v;
  endfunction

  Box#(byte) q [$];
  Box#(byte) c;
  Box#(Box#(byte)) bb;

  initial begin
    q.push_back(make(3));
    q.push_back(make(4));
    $display("queue %0d %0d", q[0].v, q[1].v);
    c = q[1].copy();
    c.v = 5;
    $display("argument %0d %0d", read(c), read(q[1]));
    bb = new(q[0]);
    $display("nested %0d", bb.v.v);
  end
endmodule
