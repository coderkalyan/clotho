// Members of an unpacked structure are independent: one is driven by a delayed
// continuous assignment, the other by procedural assign and deassign. Each of
// those statements executes while an update of the first member is in flight.
module top;
  struct {
    logic [7:0] a;
    logic [7:0] b;
  } s;
  logic [7:0] d, e;
  assign #5 s.a = d;
  initial begin
    d = 8'h01;
    e = 8'h02;
    #18 d = 8'h11;
    #2  assign s.b = e;
    #2  $display("%0d %h %h", $time, s.a, s.b);
    #2  $display("%0d %h %h", $time, s.a, s.b);
    #6  e = 8'h22;
    #1  $display("%0d %h %h", $time, s.a, s.b);
    #7  d = 8'h31;
    #2  deassign s.b;
    #1  e = 8'h32;
    #1  $display("%0d %h %h", $time, s.a, s.b);
    #2  $display("%0d %h %h", $time, s.a, s.b);
    $finish;
  end
endmodule
