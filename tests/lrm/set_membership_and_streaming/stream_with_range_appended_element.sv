// 7.10.1, 11.4.14.4: "writing to Q[$+1] is legal", and a range after it reads the element.
module top;
  byte q [$] = '{7}, a [0:2];
  int i = 1;
  initial begin
    {>>{q[i], a with [0 +: q[i]]}} = 24'h02_11_12;
    $display("%0d elements: %h %h, a %h %h %h", q.size(), q[0], q[1], a[0], a[1], a[2]);
  end
endmodule
