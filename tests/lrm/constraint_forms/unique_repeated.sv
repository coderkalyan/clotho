// A variable listed twice is one member of the group, and is not compared with itself.
// Listed alone it leaves the group with no effect; beside another variable it differs from that
// one. 18.5.4 does not mention repetition, so this is a ruling on its "group of variables".
module t;
  class C;
    rand bit x, y, z;
    constraint alone { unique {z, z}; }
    constraint beside { unique {x, x, y}; }
  endclass

  C c;
  bit seen[8];
  bit failed;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[{c.x, c.y, c.z}] = 1;
    end
    $display("failed: %0d", failed);
    $write("xyz:");
    foreach (seen[i]) if (seen[i]) $write(" %03b", i[2:0]);
    $write("\n");
  end
endmodule
