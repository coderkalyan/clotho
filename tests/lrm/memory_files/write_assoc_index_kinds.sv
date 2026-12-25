// 21.5, 21.5.3: a negative index is written as two's complement in the width of
// the index type, so -1 of a byte is ff, and an index over 32 bits is whole.
module test;
  logic [7:0] narrow [byte];
  logic [7:0] narrow_back [byte];
  logic [7:0] plain_back [int];
  logic [7:0] wide [bit [39:0]];
  logic [7:0] wide_back [bit [39:0]];
  initial begin
    narrow[-1] = 8'h11;
    narrow[3] = 8'h33;
    $writememh("memory_files_write_assoc_index_kinds.txt", narrow);
    $readmemh("memory_files_write_assoc_index_kinds.txt", narrow_back);
    foreach (narrow_back[i]) $display("read by a byte index: [%0d]=%h", i, narrow_back[i]);
    $readmemh("memory_files_write_assoc_index_kinds.txt", plain_back);
    foreach (plain_back[i]) $display("read by an int index: [%0d]=%h", i, plain_back[i]);
    wide[40'h1000000001] = 8'h44;
    $writememh("memory_files_write_assoc_index_kinds_wide.txt", wide);
    $readmemh("memory_files_write_assoc_index_kinds_wide.txt", wide_back);
    foreach (wide_back[i]) $display("40-bit index: [%h]=%h", i, wide_back[i]);
  end
endmodule
