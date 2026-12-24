// 11.4.14.4, 6.24.3: the greedy rule holds for the dynamic member of a struct, assigned or unpacked.
module top;
  struct {
    byte header;
    byte body [$];
    byte sum;
  } s;
  initial begin
    s = {>>{40'h1122334455}};
    $display("struct assigned %h %h", s.header, s.sum);
    foreach (s.body[i]) $display("  %h", s.body[i]);
    {>>{s}} = 24'h667788;
    $display("struct unpacked %h %h", s.header, s.sum);
    foreach (s.body[i]) $display("  %h", s.body[i]);
  end
endmodule
