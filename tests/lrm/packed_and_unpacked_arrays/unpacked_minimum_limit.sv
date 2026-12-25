module top;
  bit [7:0] m [16777216];
  initial begin
    m[0] = 8'h5A;
    m[8388608] = 8'h3C;
    m[16777215] = 8'hA5;
    $display("%h %h %h", m[0], m[8388608], m[16777215]);
    $display("%h %h", m[1], m[16777214]);
  end
endmodule
