// 6.8: var without a data type, or with only a range or signing, declares logic.
module top;
  var              v;
  var       [15:0] vw;
  var signed [7:0] vs;
  initial begin
    $display("initial %b %b %b", v, vw, vs);
    v = 1'b1;
    vw = 16'habcd;
    vs = 8'hff;
    $display("scalar %b", v);
    $display("range %h", vw);
    $display("signing %0d", vs);
  end
endmodule
