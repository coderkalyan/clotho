// 11.4.14, 10.8: an argument or return value of an unpacked type takes a stream as a variable of that type does.
module top;
  typedef byte row_t [2];
  typedef struct {
    byte a;
    shortint b;
  } rec_t;
  typedef byte bytes_t [$];
  logic [23:0] v = 24'h112233;
  logic [15:0] w = 16'h4455;
  bytes_t q;
  function automatic void show_row(row_t r);
    $display("array argument %h %h", r[0], r[1]);
  endfunction
  function automatic void show_rec(rec_t r);
    $display("struct argument %h %h", r.a, r.b);
  endfunction
  function automatic void show_bytes(bytes_t b);
    $write("queue argument %0d:", b.size());
    foreach (b[i]) $write(" %h", b[i]);
    $write("\n");
  endfunction
  function automatic bytes_t reversed(logic [23:0] x);
    return {<<8{x}};
  endfunction
  initial begin
    show_row({<<8{w}});
    show_rec({>>{v}});
    show_bytes({>>{v}});
    q = reversed(v);
    $write("queue return %0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
  end
endmodule
