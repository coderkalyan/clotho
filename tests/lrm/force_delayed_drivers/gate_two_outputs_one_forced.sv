// One gate drives two variables and only one is forced. The other still
// follows the gate.
module top;
  logic a, y1, y2;
  buf #5 g(y1, y2, a);
  initial begin
    a = 0;
    #10 force y1 = 0;
    #10 a = 1;
    #10 $display("forced y1=%b y2=%b", y1, y2);
    release y1;
    #1  $display("restored y1=%b y2=%b", y1, y2);
    #9  a = 0;
    #10 $display("off y1=%b y2=%b", y1, y2);
    a = 1;
    #10 $display("released y1=%b y2=%b", y1, y2);
    $finish;
  end
endmodule
