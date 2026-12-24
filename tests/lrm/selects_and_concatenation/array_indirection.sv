// 11.5.2: an address can itself be a memory word, in a value and in a target.
module t;
  logic [7:0] mem_name [0:7];
  initial begin
    mem_name[3] = 8'd5;
    mem_name[5] = 8'h77;
    $display("%h", mem_name[mem_name[3]]);
    mem_name[mem_name[3]] = 8'h21;
    $display("%h %h", mem_name[3], mem_name[5]);
  end
endmodule
