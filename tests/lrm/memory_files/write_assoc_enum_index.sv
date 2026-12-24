// 21.4.1, 21.5.3: the addresses written for an enumerated index are the
// numeric values of the names, so an array indexed by int reads them.
module test;
  typedef enum {LOW = 2, MID = 5, HIGH = 10} index_t;
  logic [7:0] mem [index_t];
  logic [7:0] back [int];
  initial begin
    mem[LOW] = 8'h22;
    mem[HIGH] = 8'haa;
    $writememh("memory_files_write_assoc_enum_index.txt", mem);
    $readmemh("memory_files_write_assoc_enum_index.txt", back);
    $display("elements %0d", back.num());
    foreach (back[i]) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
