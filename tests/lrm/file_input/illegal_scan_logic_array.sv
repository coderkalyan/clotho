// 21.3.4.3: %s reads into an unpacked array of byte; 4-state elements are not bytes.
module top;
  logic [7:0] v [0:3];
  integer code;
  initial begin
    code = $sscanf("hi", "%s", v);
    $display("%0d", code);
  end
endmodule
