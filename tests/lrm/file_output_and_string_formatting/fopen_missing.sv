// Opening a file that does not exist with an "r" or "r+" type returns zero, and does
// not create the file.
module fopen_missing;
  string name = "file_output_and_string_formatting_fopen_missing.txt";
  string types [6] = '{"r", "rb", "r+", "r+b", "rb+", "r"};
  integer f;

  initial
    for (int i = 0; i < 6; i++) begin
      f = $fopen(name, types[i]);
      $display("%s: %h", types[i], f);
    end
endmodule
