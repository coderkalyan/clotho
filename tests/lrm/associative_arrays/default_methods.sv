// 7.9.11: a default value is not an entry: reading it allocates nothing and the
// methods do not see it.
module top;
  int a[int] = '{default: 9};
  int ix, status;
  initial begin
    $display("value %0d", a[5]);
    $display("num %0d size %0d exists %0d", a.num(), a.size(), a.exists(5));
    status = a.first(ix);
    $display("first %0d", status);
    a[5] = 1;
    ix = 5;
    status = a.next(ix);
    $display("next %0d", status);
  end
endmodule
