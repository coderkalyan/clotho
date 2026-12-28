// 18.12: std::randomize() draws the elements of the arrays and queues it is
// given, without resizing them, and leaves other variables alone.
module top;
  int d[], empty[], other[];
  int q[$];
  int ok, drawn_d, drawn_q, drawn_other;

  initial begin
    d = new[6];
    other = new[3];
    repeat (4) q.push_back(0);
    ok = std::randomize(d, q, empty);
    foreach (d[i]) if (d[i] != 0) drawn_d++;
    foreach (q[i]) if (q[i] != 0) drawn_q++;
    foreach (other[i]) if (other[i] != 0) drawn_other++;
    $display("ok=%0d", ok);
    $display("d: size=%0d drawn=%0d", d.size(), drawn_d);
    $display("q: size=%0d drawn=%0d", q.size(), drawn_q);
    $display("empty: size=%0d", empty.size());
    $display("other: size=%0d drawn=%0d", other.size(), drawn_other);
  end
endmodule
