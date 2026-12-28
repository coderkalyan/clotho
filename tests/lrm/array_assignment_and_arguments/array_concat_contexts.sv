// 10.10, 10.8: an unpacked array concatenation, the empty one too, can be an argument or a return value.
module top;
  typedef byte bytes_t [$];
  byte a = 8'h11;
  byte q [$] = '{8'h22, 8'h33};
  byte d [] = '{8'h44};
  bytes_t r;
  function automatic void show(bytes_t b);
    $write("argument %0d:", b.size());
    foreach (b[i]) $write(" %h", b[i]);
    $write("\n");
  endfunction
  function automatic bytes_t twice(byte x);
    return {x, x};
  endfunction
  initial begin
    show({a, q});
    show({});
    r = twice(8'h55);
    $display("return %0d: %h %h", r.size(), r[0], r[1]);
    d = {};
    $display("dynamic array %0d", d.size());
  end
endmodule
