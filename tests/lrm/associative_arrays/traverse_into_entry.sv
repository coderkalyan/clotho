// 7.8.7, 7.9.4 to 7.9.6: the index argument of a traversal method is passed by
// reference, so a nonexistent element given there is allocated, even if the method
// finds nothing.
module top;
  int none[int], a[int], b[int], n[int][int], w[string];
  int d[int] = '{default: 7};
  string names[int];
  int status, calls;
  function automatic int where();
    calls++;
    return 8;
  endfunction
  initial begin
    status = none.first(b[5]);
    $display("empty first %0d exists %0d", status, b.exists(5));
    status = none.next(d[5]);
    $display("empty next %0d exists %0d value %0d", status, d.exists(5), d[5]);
    a[10] = 1;
    a[20] = 2;
    status = a.last(n[1][2]);
    $display("nested last %0d value %0d", status, n[1][2]);
    w["k"] = 1;
    status = w.first(names[3]);
    $display("string first %0d value %s", status, names[3]);
    b[8] = 10;
    status = a.next(b[where()]);
    $display("next %0d value %0d calls %0d", status, b[8], calls);
  end
endmodule
