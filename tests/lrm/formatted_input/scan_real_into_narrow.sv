// 21.3.4.3: if the integral variable is too small for the rounded value, the LSBs
// are transferred. 301 is 12d in hexadecimal and 1e19 is 8ac7230489e80000, above the
// range of a signed 64-bit integer. The real nearest to 1e30 is a multiple of 2**47,
// so its low 32 bits are zero.
module scan_real_into_narrow;
  logic [7:0] v;
  integer i;
  integer code;
  initial begin
    code = $sscanf("300.7", "%f", v);
    $display("%0d %h", code, v);
    code = $sscanf("-2.5", "%f", v);
    $display("%0d %h", code, v);
    code = $sscanf("1e19", "%f", i);
    $display("%0d %h", code, i);
    i = 7;
    code = $sscanf("1e30", "%f", i);
    $display("%0d %h", code, i);
  end
endmodule
