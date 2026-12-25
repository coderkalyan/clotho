// In %h and %o each digit is judged by its own bits: lowercase when all of
// them are x or all are z, uppercase otherwise, x before z. The leftmost digit
// has only the bits that exist. %b prints each bit.
module top;
  initial begin
    $display("%h", 14'bx01010);
    $display("%h %o", 12'b001xxx101x01, 12'b001xxx101x01);
    $display("%h %o", 8'bzzzzzz01, 8'bzzzzzz01);
    $display("%h", 8'bxz01_xxzz);
    $display("%b", 4'b01xz);
  end
endmodule
