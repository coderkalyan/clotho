// 21.5.3: an associative array is written with addresses, so that a sparse one
// is read back as it was.
module test;
  logic [7:0] mem [int];
  logic [7:0] back [int];
  initial begin
    mem[3] = 8'h33;
    mem[4] = 8'h44;
    mem[26] = 8'haa;
    $writememh("memory_files_write_assoc.txt", mem);
    $readmemh("memory_files_write_assoc.txt", back);
    $display("elements %0d", back.num());
    foreach (back[i]) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
