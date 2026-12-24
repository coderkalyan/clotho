// 11.4.14.3: unpacking into an array or struct visits its parts in the order packing does.
module top;
  byte down [1:0];
  byte arr [0:5];
  struct {
    byte first;
    shortint second;
  } s;
  initial begin
    {>>{down, s}} = 40'h1122334455;
    $display("array %h %h", down[1], down[0]);
    $display("struct %h %h", s.first, s.second);
    {<<16{arr}} = 48'h112233445566;
    $display("re-ordered array %h %h %h %h %h %h", arr[0], arr[1], arr[2], arr[3], arr[4], arr[5]);
  end
endmodule
