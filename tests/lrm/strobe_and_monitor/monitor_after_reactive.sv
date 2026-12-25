// A change in the Active region and one in the Reactive region of the same step give one display.
module top;
  logic go = 0;
  logic [7:0] b;

  tb p (.go(go), .b(b));

  initial begin
    $monitor("go=%b b=%0d", go, b);
    #10 go = 1;
  end
endmodule

program tb (input logic go, output logic [7:0] b);
  initial begin
    @(posedge go) b = 5;
    #10 $finish;
  end
endprogram
