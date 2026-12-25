// Output to a descriptor that has been closed is dropped, for a file descriptor and for a
// multichannel descriptor, and the run continues.
module output_closed_descriptor;
  integer fd, mcd;

  task show(string label, string name);
    integer r, ch;
    r = $fopen(name, "r");
    $write("%s [", label);
    ch = $fgetc(r);
    while (ch != -1) begin
      $write("%c", ch[7:0]);
      ch = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    fd = $fopen("file_output_and_string_formatting_output_closed_descriptor_1.txt", "w");
    $fwrite(fd, "kept");
    $fclose(fd);
    $fwrite(fd, " lost");
    mcd = $fopen("file_output_and_string_formatting_output_closed_descriptor_2.txt");
    $fwrite(mcd, "kept");
    $fclose(mcd);
    $fdisplay(mcd, " lost");
    $display("still running");
    show("fd", "file_output_and_string_formatting_output_closed_descriptor_1.txt");
    show("mcd", "file_output_and_string_formatting_output_closed_descriptor_2.txt");
  end
endmodule
