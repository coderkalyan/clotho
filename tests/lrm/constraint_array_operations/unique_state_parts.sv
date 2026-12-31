// A state array listed twice is in the group once, and parts of it that do not overlap are
// each in the group (18.5.4). Each call gives x a value that no listed element has.
module t;
  class C;
    rand bit [2:0] x;
    bit [2:0] s[4] = '{0, 1, 2, 3};
    constraint twice { unique {x, s, s}; }
    constraint parts { unique {x, s[0:1], s[2:3]}; }
    constraint mixed { unique {x, s[0:0], s[3]}; }
  endclass

  C c = new;
  bit seen[8];
  bit failed;

  initial begin
    for (int b = 0; b < 3; b++) begin
      c.constraint_mode(0);
      case (b)
        0: c.twice.constraint_mode(1);
        1: c.parts.constraint_mode(1);
        2: c.mixed.constraint_mode(1);
      endcase
      seen = '{default: 0};
      repeat (300) begin
        if (c.randomize() != 1) failed = 1;
        seen[c.x] = 1;
      end
      $write("%0d:", b);
      foreach (seen[i]) if (seen[i]) $write(" %0d", i);
      $write("\n");
    end
    $display("failed: %0d", failed);
  end
endmodule
