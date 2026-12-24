// 11.4.14.4: the first dynamic target takes all but the later fixed-size items; other dynamic ones end empty.
module top;
  byte header, trailer;
  byte first [$];
  byte second [$] = '{9};
  initial begin
    {>>{header, first, trailer, second}} = 40'h1122334455;
    $display("header %h", header);
    $display("first %0d", first.size());
    foreach (first[i]) $display("  %h", first[i]);
    $display("trailer %h", trailer);
    $display("second %0d", second.size());
  end
endmodule
