// A field width replaces the automatic size. Decimal is padded with spaces,
// the other radices with zeros, and a value that does not fit is not cut.
module top;
  initial begin
    $display(":%d:", 32'd10);
    $display(":%3d:", 32'd5);
    $display(":%3d:", 32'd100);
    $display(":%3d:", 32'd1234);
    $display(":%12d:", 32'd5);
    $display(":%3h:", 32'h5);
    $display(":%3h:", 32'h100);
    $display(":%3h:", 32'h1234);
    $display(":%10h:", 8'h05);
    $display(":%1h:", 8'h05);
    $display(":%4o:", 32'o5);
    $display(":%6b:", 4'b0010);
    $display(":%4h:", 4'hz);
    $display(":%4d:", 8'bx);
  end
endmodule
