// 21.4, 21.4.3, 21.5: start and finish addresses select whole rows to write.
// The last words of back would show any others.
module test;
  logic [7:0] mem [0:3][0:1] = '{'{8'h00, 8'h01}, '{8'h10, 8'h11},
                                 '{8'h20, 8'h21}, '{8'h30, 8'h31}};
  logic [7:0] back [0:5] = '{default: 8'hee};
  initial begin
    $writememh("memory_files_write_multi_range.txt", mem, 1, 2);
    $readmemh("memory_files_write_multi_range.txt", back);
    for (int i = 0; i <= 5; i++) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
