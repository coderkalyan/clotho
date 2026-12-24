// %m prints the whole path of the instance that runs the task, from its own
// top-level module down. It takes no argument, wherever it stands.
module leaf #(parameter int T = 1);
  initial #T $display("[%0d] %m [%0d] %m", 7, 8);
endmodule

module mid;
  leaf #(1) a ();
  leaf #(2) b ();
  leaf #(3) an_instance_name_much_longer_than_a_fixed_buffer_of_sixty_four_characters_holds ();
endmodule

module top;
  mid m ();
  initial $display("%m");
endmodule

module other_root;
  initial #4 $display("%m");
endmodule
