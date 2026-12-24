// A whole queue or dynamic array can pass through an input or output variable port,
// with its size.
module m(input var int p [$], output var int d []);
  initial d = '{7, 8, 9};
endmodule

module top;
  int q [$] = {4, 5};
  int e [];
  m u(q, e);
  initial begin
    #1;
    $display("queue input %0d elements, last %0d", u.p.size(), u.p[1]);
    $display("dynamic array output %0d elements, last %0d", e.size(), e[2]);
    q = {6};
    #1;
    $display("queue input %0d elements, first %0d", u.p.size(), u.p[0]);
  end
endmodule
