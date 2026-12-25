// 21.3.4.2: $fgets takes an unpacked array of byte; 4-state elements are not bytes.
module top;
  logic [7:0] v [0:3];
  integer fd, code;
  initial begin
    fd = $fopen("file_input_illegal_fgets_logic_array.txt", "w+");
    code = $fgets(v, fd);
    $display("%0d", code);
  end
endmodule
