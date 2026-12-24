// 21.4, 21.5: start and finish addresses select elements of an associative
// array too, and the addresses between them without an element are skipped.
module test;
  logic [7:0] mem [int];
  logic [7:0] back [int];
  initial begin
    mem[0] = 8'h00;
    mem[1] = 8'h11;
    mem[5] = 8'h55;
    mem[6] = 8'h66;
    $writememh("memory_files_write_assoc_range.txt", mem, 1, 5);
    $readmemh("memory_files_write_assoc_range.txt", back);
    $display("elements %0d", back.num());
    foreach (back[i]) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
