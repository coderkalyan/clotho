// 21.5, 21.5.2, 21.4.2: enumerated values are written as the numeric values
// that $readmemh takes, not as names or positions.
module test;
  typedef enum {ALPHA = 1, BETA = 0, GAMMA = 18} name_t;
  name_t mem [0:2] = '{GAMMA, BETA, ALPHA};
  logic [31:0] back [0:2];
  initial begin
    $writememh("memory_files_write_enum.txt", mem);
    $readmemh("memory_files_write_enum.txt", back);
    for (int i = 0; i <= 2; i++) $display("back[%0d]=%0d", i, back[i]);
  end
endmodule
