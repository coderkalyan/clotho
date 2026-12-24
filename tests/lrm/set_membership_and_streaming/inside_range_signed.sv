// 11.4.13 with 11.4.4: signed bounds make a signed comparison of a signed value, unsigned bounds an unsigned one.
module top;
  logic signed [3:0] s;
  byte b = -3;
  initial begin
    s = -3;
    $display("%0d signed bounds %b", s, s inside {[-5:5]});
    s = -6;
    $display("%0d signed bounds %b", s, s inside {[-5:5]});
    $display("%0d unsigned bounds %b", b, b inside {[8'd5:8'd255]});
    $display("%0d unsigned bound with $ %b", b, b inside {[$:8'd5]});
  end
endmodule
