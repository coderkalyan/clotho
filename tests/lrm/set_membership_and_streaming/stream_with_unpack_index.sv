// 11.4.14.4: a single expression in a with is the index of one element, not a number of elements.
module top;
  byte d [];
  byte last;
  initial begin
    {>>{d with [2], last}} = 16'hAA01;
    $display("size %0d element %h last %h", d.size(), d[2], last);
    {>>{d with [1], last}} = 16'hBB02;
    $display("size %0d elements %h %h last %h", d.size(), d[1], d[2], last);
  end
endmodule
