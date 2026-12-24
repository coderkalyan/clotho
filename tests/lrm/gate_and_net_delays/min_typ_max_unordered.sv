// 28.16.1: nets and continuous assignments, to nets and to variables, take triples too,
// and min need not be least.
// Which member is used is the tool's choice, so only membership is printed.
module top;
  logic a = 0;
  wire #(9:5:7) w;
  wire y;
  logic v;
  time start, seen_w, seen_y, seen_v;
  assign w = a;
  assign #(8:4:6, 3:1:2) y = a;
  assign #(8:4:6) v = a;
  always @(w) seen_w = $time;
  always @(y) seen_y = $time;
  always @(v) seen_v = $time;

  function automatic bit one_of(time t, time a, time b, time c);
    return t == a || t == b || t == c;
  endfunction

  initial begin
    #100 start = $time; a = 1;
    #50 $display("w=%b net %b", w, one_of(seen_w - start, 9, 5, 7));
    $display("y=%b rise %b", y, one_of(seen_y - start, 8, 4, 6));
    $display("v=%b variable %b", v, one_of(seen_v - start, 8, 4, 6));
    start = $time; a = 0;
    #50 $display("y=%b fall %b", y, one_of(seen_y - start, 3, 1, 2));
    $finish;
  end
endmodule
