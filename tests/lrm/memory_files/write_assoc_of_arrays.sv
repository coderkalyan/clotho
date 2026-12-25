// 21.4.3, 21.5.3: in an associative array of arrays, the addresses written are
// those of whole elements.
module test;
  logic [7:0] mem [int][0:1];
  logic [7:0] back [int][0:1];
  initial begin
    mem[5] = '{8'h51, 8'h52};
    mem[9] = '{8'h91, 8'h92};
    $writememh("memory_files_write_assoc_of_arrays.txt", mem);
    $readmemh("memory_files_write_assoc_of_arrays.txt", back);
    $display("elements %0d", back.num());
    $display("back[5]: %h %h", back[5][0], back[5][1]);
    $display("back[9]: %h %h", back[9][0], back[9][1]);
  end
endmodule
