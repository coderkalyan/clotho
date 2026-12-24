// A change made by force or release is a change like any other.
module top;
  logic a, d;
  wire w;

  assign w = a;

  initial begin
    $monitor("%0d: w=%b d=%b", $time, w, d);
    a = 0;
    d = 0;
    #10 force w = 1'b1;
    #10 force d = 1'b1;
    #10 release w;
    #10 release d;
    #10 d = 0;
    #10 $finish;
  end
endmodule
