// 11.4.14.4, 13.5.2, 20.6.2: the size of a range does not come from the stream if it is read through a `ref` argument whose
// type no operand has, or only asks for the type of an operand. So a queue before the range leaves room for it, and `<<`
// takes the leftmost bits of a longer source.
module top;
  byte src [$] = '{8'h11, 8'h22, 8'hCC, 8'h01, 8'h02};
  byte q [$], tail [$], crc;
  int two = 2, one = 1;
  task automatic show(string name);
    $display("%s: q %p crc %h tail %p", name, q, crc, tail);
    tail = {};
  endtask
  task automatic by_reference(ref int count);
    {>>{q, crc, tail with [0 +: count]}} = src;
    show("queue first");
    q = {};
    {<<8{crc, tail with [0 +: count]}} = src;
    show("reversed");
  endtask
  task automatic constant_reference(const ref int count, ref byte last);
    {>>{q, last, tail with [0 +: count]}} = src;
    show("two references");
  endtask
  initial begin
    by_reference(two);
    constant_reference(two, crc);
    {>>{q, crc, tail with [0 +: one * ($bits(crc) / 4)]}} = src;
    show("$bits");
  end
endmodule
