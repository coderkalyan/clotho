// A $strobe called in the Active region prints after the Reactive region and the design's response to it.
module top;
  logic go = 0;
  logic [7:0] b;
  logic [7:0] c;

  tb p (.go(go), .b(b));

  always @(b) c <= b + 1;

  initial begin
    #10 go = 1;
    $strobe("go=%b b=%0d c=%0d", go, b, c);
  end
endmodule

program tb (input logic go, output logic [7:0] b);
  initial begin
    @(posedge go) b = 5;
    #10 $finish;
  end
endprogram
