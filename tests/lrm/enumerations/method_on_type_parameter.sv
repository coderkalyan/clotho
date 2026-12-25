// 6.19.5, 6.20.3: through a type parameter the methods go by the members of the type given to
// each instance.
typedef enum {A = 3, B = 1} two_t;
typedef enum {X, Y, Z = 7} three_t;

module walk #(parameter int AT = 1, parameter type T = two_t);
  T v;
  initial begin
    #AT;
    v = v.first();
    forever begin
      $display("%s %0d", v.name(), v);
      if (v == v.last()) break;
      v = v.next();
    end
  end
endmodule

module top;
  walk #(.AT(1), .T(two_t))   w2();
  walk #(.AT(2), .T(three_t)) w3();
endmodule
