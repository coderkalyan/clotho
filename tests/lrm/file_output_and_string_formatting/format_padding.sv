// The zeros that fill up a variable holding the format are padding, not characters of
// the format. Each result goes to a variable in which extra characters would show.
module format_padding;
  logic [63:0] vector_format;
  byte array_format [0:7];
  byte to_array [0:3];
  logic [31:0] to_vector;

  initial begin
    vector_format = "v=%0d";
    array_format = '{default: 8'd0};
    array_format[0] = "a";
    array_format[1] = "=";
    array_format[2] = "%";
    array_format[3] = "0";
    array_format[4] = "d";
    $sformat(to_array, vector_format, 3);
    $sformat(to_vector, array_format, 4);
    $display("vector format: %h %h %h %h",
             to_array[0], to_array[1], to_array[2], to_array[3]);
    $display("array format: %h", to_vector);
  end
endmodule
