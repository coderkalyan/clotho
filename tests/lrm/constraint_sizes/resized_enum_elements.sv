// Elements that a resize adds are random variables of the enum type. They take
// named values only, although their default value 0 has no name.
module top;
  typedef enum bit [2:0] {A = 3, B = 5} letter_t;

  class C;
    rand letter_t d[];
    constraint c { d.size() inside {[1:3]}; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      for (int i = 0; i < c.d.size(); i++) seen[c.d[i]] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
