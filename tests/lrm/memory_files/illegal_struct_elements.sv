// 21.4.1: the elements are packed data, not unpacked structures.
module test;
  typedef struct {logic [7:0] value;} item_t;
  item_t mem [0:3];
  initial begin
    $readmemh("memory_files_illegal_struct_elements.txt", mem);
    $display("%h", mem[0].value);
  end
endmodule
