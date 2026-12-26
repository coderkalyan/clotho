// 21.3.4.3: an unpacked array of byte is a destination for %s only. A real number
// has no conversion to it.
module scan_real_into_byte_array;
  byte b [0:7];
  integer code;
  initial code = $sscanf("2.5", "%f", b);
endmodule
