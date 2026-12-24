// 23.4: the same module name can stand for different modules in different parts of a
// design. An instantiation takes the nested module before the outermost one.
module leaf;
  initial #3 $display("outermost leaf");
endmodule

module part1;
  module leaf;
    initial #1 $display("leaf of part1");
  endmodule
  leaf u();
endmodule

module part2;
  module leaf;
    initial #2 $display("leaf of part2");
  endmodule
  leaf u();
endmodule

module top;
  part1 p1();
  part2 p2();
  leaf u();
endmodule
