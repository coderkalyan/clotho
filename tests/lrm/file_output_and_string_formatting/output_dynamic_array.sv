// A dynamic array or a queue of byte is an unpacked array of byte too. The assignment
// gives it one element for each character, whatever its size was.
module output_dynamic_array;
  byte d [];
  byte q [$];

  initial begin
    d = new[6];
    q.push_back(8'd1);
    $swrite(d, "n=%0d", 12);
    $sformat(q, "%0d", 567);
    $write("dynamic array, size %0d:", d.size());
    for (int i = 0; i < d.size(); i++) $write(" %h", d[i]);
    $write("\n");
    $write("queue, size %0d:", q.size());
    for (int i = 0; i < q.size(); i++) $write(" %h", q[i]);
    $write("\n");
  end
endmodule
