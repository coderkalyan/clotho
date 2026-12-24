// 28.16.1: each of the rise, fall and turn-off delays can be a min:typ:max triple.
// Which member is used is the tool's choice, so only membership is printed.
module top;
  logic d = 0, en = 1;
  wire y;
  time start, seen;
  bufif1 #(5:7:9, 10:12:14, 15:18:21) g(y, d, en);
  always @(y) seen = $time;

  function automatic bit one_of(time v, time a, time b, time c);
    return v == a || v == b || v == c;
  endfunction

  initial begin
    #100 start = $time; d = 1;
    #50 $display("y=%b rise %b", y, one_of(seen - start, 5, 7, 9));
    start = $time; d = 0;
    #50 $display("y=%b fall %b", y, one_of(seen - start, 10, 12, 14));
    start = $time; en = 0;
    #50 $display("y=%b turn-off %b", y, one_of(seen - start, 15, 18, 21));
    $finish;
  end
endmodule
