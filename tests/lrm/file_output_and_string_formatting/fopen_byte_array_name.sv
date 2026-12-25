// A file name cannot be an unpacked array of byte, although a format can.
module fopen_byte_array_name;
  byte name [0:3];
  integer f;
  initial f = $fopen(name, "r");
endmodule
