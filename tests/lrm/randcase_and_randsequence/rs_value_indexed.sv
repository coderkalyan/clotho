// 18.17.7: a production can return a dynamic or an associative array. It
// appears once in the rule, so an index after its name selects an element of
// the value, not an appearance.
module top;
  typedef int dyn_t[];
  typedef int map_t[string];

  initial
    randsequence (main)
      main    : d { dyn_t t = d; $display("dynamic: %0d elements, %0d %0d", t.size(), d[0], d[1]); }
                m { map_t t = m; $display("associative: %0d element, %0d", t.num(), m["k"]); }
              ;
      dyn_t d : { dyn_t t = new[2]; t[0] = 7; t[1] = 8; return t; } ;
      map_t m : { map_t t; t["k"] = 9; return t; } ;
    endsequence
endmodule
