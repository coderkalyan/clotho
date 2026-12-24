// 11.4.14, 6.24.3: a string target takes the bytes of a queue of strings, or of a string and a byte queue.
module top;
  string names [$] = '{"ab", "", "cde"};
  string hi = "hi";
  string t;
  byte bytes [$] = '{8'h61, 8'h62};
  initial begin
    t = {>>{names}};
    $display("queue of strings %s %0d", t, t.len());
    t = {>>{hi, bytes}};
    $display("string then bytes %s %0d", t, t.len());
  end
endmodule
