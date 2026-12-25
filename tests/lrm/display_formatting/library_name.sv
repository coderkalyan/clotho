// %l prints the library and the cell of the module instance, not the instance
// name, and takes no argument. A file that no library map mentions is compiled
// into the library work.
module leaf_cell;
  initial #1 $display("%l");
endmodule

module top;
  leaf_cell u ();
  initial $display("%L %0d", 5);
endmodule
