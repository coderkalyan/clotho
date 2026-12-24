// 18.17.7, 6.8: a production that ends without return leaves the variable of
// its caller at the default value of the type. Each generation of the caller
// has a new variable, so nothing remains of an earlier return.
module top;
  int generation;

  initial
    randsequence (main)
      main             : number { $display("int: %0d", number); }
                         bits   { $display("logic: %b", bits); }
                         text   { $display("string: [%s]", text); }
                         repeat (2) caller
                       ;
      int number       : { ; } ;
      logic [3:0] bits : { ; } ;
      string text      : { ; } ;
      caller           : once { $display("generation %0d: %0d", generation, once); } ;
      int once         : { generation++; if (generation == 1) return 5; } ;
    endsequence
endmodule
