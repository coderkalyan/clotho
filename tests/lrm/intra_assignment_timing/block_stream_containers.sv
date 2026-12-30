// 9.4.5, 11.4.14: the source of a blocking intra-assignment is packed before the wait and the
// targets of a stream are written after it, with strings, queues and `with` ranges on either side.
module top;
  event go;
  string s = "ab", t, u;
  byte src [$] = '{8'h11, 8'h22};
  byte dst [$], tail [$];
  byte arr [2];
  byte n, m;
  int i = 0;

  initial begin
    #1;
    s = "zz";
    src = '{8'h11 + 8'h88};
    -> go;
  end

  initial begin
    fork
      {>>{t}} = @go s;
      {<<8{n, dst}} = @go {>>{src}};
      u = @go {>>{s, src}};
    join
    $display("%s %s", t, s);
    $display("%h %p", n, dst);
    $display("%0d %0d %0d %0d %0d", u.len(), u.getc(0), u.getc(1), u.getc(2), u.getc(3));
    s = "cd";
    src = '{8'h33, 8'h44, 8'h55};
    fork #1 begin s = "xx"; src = '{8'h00}; i = 0; end join_none
    {>>{m, tail}} = #2 {>>{src, s}};
    $display("%h %p", m, tail);
    s = "ef";
    fork #1 begin s = "yy"; i = 1; end join_none
    {>>{arr with [i]}} = #2 {>>{s.getc(0)}};
    $display("%p", arr);
    arr = #1 {<<8{arr[0], arr[1]}};
    $display("%p", arr);
    $finish;
  end
endmodule
